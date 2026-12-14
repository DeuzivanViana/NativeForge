// A device's page: RSSI chart and statistics, link-layer facts, decoded payloads, the
// advertisement field by field, the raw AD structures and the GATT inspection.
#include "app.h"

#include <algorithm>
#include <cmath>

using namespace halo;

namespace {

constexpr float kPad = 14;

// Every section is measured first (draw = false), then its card is drawn and its rows on top.
template <typename Body>
void section(const std::string& title, float x, float& y, float w, Body&& body) {
    if (!title.empty()) {
        drawText(title, x + U(4), y, U(11), pal::dim, Face::Bold);
        y += U(22);
    }
    const float height = body(false, y + U(kPad)) + U(kPad) * 2;
    if (y + height > 0 && y < ui.height) {  // off screen: skip the drawing
        card({x, y, w, height});
        body(true, y + U(kPad));
    }
    y += height + U(16);
}

float row(bool draw, const std::string& key, const std::string& value, float x, float y, float w, Face face = Face::Sans,
          Color color = pal::text) {
    const float keyW = std::min(U(120), w * 0.38f);
    if (draw) drawText(key, x, y, U(11.5f), pal::dim);
    const float h = drawWrapped(value.empty() ? "--" : value, x + keyW, y, U(11.5f), color, w - keyW, face, draw);
    return std::max(U(20), h + U(5));
}

std::string yesNo(bool value) { return value ? "yes" : "no"; }

std::string uuidLine(const Uuid& u) {
    const std::string name = u.name();
    return name.empty() ? u.text() : name + "  " + u.text();
}

void rssiChart(const Device& d, Rectangle a, double started) {
    // Grid every 10 dB between -100 and -30.
    for (int level = -100; level <= -30; level += 10) {
        const float y = a.y + a.height - (level + 100) / 70.0f * a.height;
        DrawLineEx({a.x, y}, {a.x + a.width, y}, std::max(1.0f, U(0.5f)), alpha(pal::line, level % 20 == 0 ? 1.0f : 0.5f));
        if (level % 20 == 0) drawText(format("%d", level), a.x + U(2), y - U(11), U(8.5f), pal::faint);
    }
    if (d.samples.empty()) return;
    const float end = static_cast<float>(now() - started);
    auto px = [&](float t) { return a.x + a.width - (end - t) / kHistorySeconds * a.width; };
    auto py = [&](float rssi) { return a.y + a.height - (std::clamp(rssi, -100.0f, -30.0f) + 100) / 70.0f * a.height; };
    float smooth = d.samples.front().rssi;
    Vector2 previous{px(d.samples.front().time), py(smooth)};
    for (const Device::Sample& s : d.samples) {
        if (px(s.time) < a.x) continue;
        DrawCircleV({px(s.time), py(s.rssi)}, U(1.3f), alpha(rssiColor(s.rssi), 0.45f));
        smooth += 0.25f * (s.rssi - smooth);
        const Vector2 point{px(s.time), py(smooth)};
        if (previous.x >= a.x) DrawLineEx(previous, point, std::max(1.5f, U(1.8f)), pal::accent);
        previous = point;
    }
    drawText(format("-%.0f s", kHistorySeconds), a.x, a.y + a.height + U(4), U(8.5f), pal::faint);
    drawTextRight("now", a.x + a.width, a.y + a.height + U(4), U(8.5f), pal::faint);
}

}  // namespace

void drawDetail(App& app, Rectangle area) {
    const double t = now();
    const float x = U(16), w = area.width - U(32);

    // Top bar: back and copy.
    const Rectangle back{0, area.y, U(56), U(48)};
    chevron({U(24), area.y + U(24)}, U(14), true, pal::text);
    drawText("Devices", U(38), area.y + U(15), U(13), pal::dim);
    if (tapped(back) || tapped({U(30), area.y, U(80), U(48)})) {
        app.detailOpen = false;
        return;
    }
    const Device* found = findDevice(app, app.selected);
    if (found == nullptr) {
        drawTextCenter("This device was forgotten", area.width / 2, area.y + U(120), U(13), pal::dim);
        return;
    }
    const Device d = *found;  // a copy: the list may be refreshed while drawing
    if (button({x + w - U(72), area.y + U(8), U(72), U(32)}, "Copy")) {
        platform::copyText(deviceReport(d));
        showToast(app, "Device details copied");
    }

    const Rectangle view{0, area.y + U(50), area.width, area.height - U(50)};
    app.detailScroll.update(view);
    beginClip(view);
    const float start = view.y + U(4) - app.detailScroll.offset;
    float y = start;
    const bool stale = t - d.lastSeen > 10;

    // ---- identity
    section("", x, y, w, [&](bool draw, float top) {
        if (draw) signalArcs({x + U(34), top + U(26)}, U(24), stale ? -127 : d.smooth, t - d.lastSeen < 0.12);
        const float tx = x + U(70), tw = w - U(70) - U(kPad);
        float h = drawWrapped(d.title(), tx, top, U(18), pal::text, tw, Face::Bold, draw);
        if (draw) drawText(d.address, tx, top + h + U(2), U(12), pal::dim, Face::Mono);
        h += U(22);
        std::string what = d.analysis.kind;
        const std::string maker = !d.analysis.brand.empty() ? d.analysis.brand : d.vendor ? d.vendor : "";
        if (!maker.empty() && what.find(maker) == std::string::npos) what = what.empty() ? maker : maker + " · " + what;
        if (!what.empty() && what != d.title()) {
            h += drawWrapped(what, tx, top + h, U(11.5f), pal::dim, tw, Face::Sans, draw);
        }
        float px = tx;
        const float py = top + h + U(4);
        auto add = [&](const std::string& text, Color color) {
            const float pw = pillWidth(text, 9);
            if (px + pw > tx + tw) return;
            if (draw) pill(px, py, text, color, 9);
            px += pw + U(4);
        };
        add(addressKindShort(d.kind), pal::dim);
        add(d.transports == 3 ? "DUAL" : d.transports == kClassic ? "BR/EDR" : "LE", pal::accent);
        if (d.bonded) add("PAIRED", pal::green);
        for (const std::string& tag : tagNames(d.analysis.tags)) add(tag, tag == "TRACKER" ? pal::red : pal::teal);
        return std::max(U(56), h + U(24));
    });
    if (d.isTracker()) {
        section("", x, y, w, [&](bool draw, float top) {
            return drawWrapped("Looks like a location tracker. One that keeps following you across places, with a strong and "
                               "steady signal, may be travelling with you: check your bags and car.",
                               x + U(kPad), top, U(11.5f), pal::amber, w - U(kPad) * 2, Face::Sans, draw);
        });
    }

    // ---- signal
    section("SIGNAL", x, y, w, [&](bool draw, float top) {
        const float ix = x + U(kPad), iw = w - U(kPad) * 2;
        if (draw) {
            const std::string value = format("%.0f", d.smooth);
            drawText(value, ix, top - U(2), U(30), stale ? pal::faint : rssiColor(d.smooth), Face::Bold);
            drawText("dBm", ix + textWidth(value, U(30), Face::Bold) + U(5), top + U(14), U(11), pal::dim);
            drawTextRight("≈ " + distanceText(d.distance()), ix + iw, top, U(18), pal::text, Face::Bold);
            drawTextRight(format("%s %d dBm at 1 m, n = %.1f", d.referenceIsMeasured() ? "advertised" : "assumed", d.referencePower(),
                                 kPathLossExponent),
                          ix + iw, top + U(22), U(9.5f), pal::faint);
            rssiChart(d, {ix, top + U(44), iw, U(110)}, app.stats.started);
        }
        float yy = top + U(44) + U(110) + U(22);
        const struct {
            const char* label;
            std::string value;
        } stats[] = {{"AVG", format("%.1f", d.meanRssi())},
                     {"SD", format("%.1f", d.deviation())},
                     {"MIN", format("%.0f", d.minRssi)},
                     {"MAX", format("%.0f", d.maxRssi)},
                     {"PACKETS", format("%llu", static_cast<unsigned long long>(d.packets))}};
        const float cell = iw / 5;
        for (int i = 0; i < 5; i++) {
            if (!draw) continue;
            drawText(stats[i].label, ix + cell * i, yy, U(9), pal::faint, Face::Bold);
            drawText(stats[i].value, ix + cell * i, yy + U(13), U(14), pal::text, Face::Bold);
        }
        return yy + U(32) - top;
    });

    // ---- decoded payloads
    for (const Finding& f : d.findings) {
        section("", x, y, w, [&](bool draw, float top) {
            const float ix = x + U(kPad), iw = w - U(kPad) * 2;
            if (draw) {
                DrawCircleV({ix + U(4), top + U(7)}, U(3.5f), pal::teal);
                drawText(f.title, ix + U(14), top, U(13), pal::text, Face::Bold);
            }
            float yy = top + U(24);
            for (const Fact& fact : f.facts) {
                const bool hexValue = fact.value.size() > 24 && fact.value.find_first_not_of("0123456789ABCDEFabcdef -:") == std::string::npos;
                yy += row(draw, fact.label, fact.value, ix, yy, iw, hexValue ? Face::Mono : Face::Sans);
            }
            return yy - top;
        });
    }

    // ---- link layer
    section("LINK", x, y, w, [&](bool draw, float top) {
        const float ix = x + U(kPad), iw = w - U(kPad) * 2;
        const Observation& o = d.last;
        float yy = top;
        yy += row(draw, "Address type", std::string(addressKindName(d.kind)) + (o.addressType < 0 && d.transports != kClassic ? " (from the address bits)" : ""), ix, yy, iw);
        if (d.vendor) yy += row(draw, "Vendor (OUI)", d.vendor, ix, yy, iw);
        static const char* const types[] = {"unknown", "Classic", "LE", "dual mode"};
        yy += row(draw, "Android type", types[std::clamp(o.deviceType, 0, 3)], ix, yy, iw);
        yy += row(draw, "Bond", o.bondState == 12 ? "paired" : o.bondState == 11 ? "pairing" : "not paired", ix, yy, iw);
        if (d.transports & kLe) {
            const float interval = d.intervalMs();
            yy += row(draw, "Interval", interval > 0 ? format("%.0f ms (%.1f Hz), median of %zu gaps", interval, 1000 / interval, d.intervalsMs.size())
                                                     : std::string("measuring…"), ix, yy, iw);
            yy += row(draw, "Connectable", yesNo(o.connectable), ix, yy, iw);
            yy += row(draw, "PDU", o.legacy ? "legacy advertising" : "extended advertising (Bluetooth 5)", ix, yy, iw);
            yy += row(draw, "PHY", o.secondaryPhy ? phyName(o.primaryPhy) + " primary, " + phyName(o.secondaryPhy) + " secondary"
                                                  : phyName(o.primaryPhy), ix, yy, iw);
            if (o.sid != 255) yy += row(draw, "Advertising SID", format("%d", o.sid), ix, yy, iw);
            if (o.txPower != 127) yy += row(draw, "TX power", format("%d dBm", o.txPower), ix, yy, iw);
            if (o.periodicInterval) yy += row(draw, "Periodic interval", format("%.2f ms", o.periodicInterval * 1.25), ix, yy, iw);
            yy += row(draw, "Payload changes", format("%d", d.payloadChanges), ix, yy, iw);
        }
        yy += row(draw, "First seen", agoText(t - d.firstSeen), ix, yy, iw);
        yy += row(draw, "Last seen", agoText(t - d.lastSeen), ix, yy, iw);
        return yy - top;
    });

    // ---- Classic
    if (d.classOfDevice) {
        section("CLASS OF DEVICE", x, y, w, [&](bool draw, float top) {
            const float ix = x + U(kPad), iw = w - U(kPad) * 2;
            float yy = top;
            yy += row(draw, "Raw", format("0x%06X", d.classOfDevice), ix, yy, iw, Face::Mono);
            yy += row(draw, "Major", majorClassName(d.classOfDevice), ix, yy, iw);
            yy += row(draw, "Minor", minorClassName(d.classOfDevice), ix, yy, iw);
            std::string services;
            for (const std::string& s : serviceClassNames(d.classOfDevice)) services += (services.empty() ? "" : ", ") + s;
            yy += row(draw, "Services", services, ix, yy, iw);
            return yy - top;
        });
    }

    // ---- advertisement fields
    const Advert& a = d.advert;
    if (!a.structures.empty()) {
        section("ADVERTISEMENT", x, y, w, [&](bool draw, float top) {
            const float ix = x + U(kPad), iw = w - U(kPad) * 2;
            float yy = top;
            if (a.flags >= 0) yy += row(draw, "Flags", format("0x%02X  ", a.flags) + flagsText(a.flags), ix, yy, iw);
            if (!a.name.empty()) yy += row(draw, a.completeName ? "Name" : "Short name", a.name, ix, yy, iw);
            for (const Uuid& u : a.services) yy += row(draw, "Service", uuidLine(u), ix, yy, iw, u.isSig() ? Face::Sans : Face::Mono);
            for (const Uuid& u : a.solicited) yy += row(draw, "Solicits", uuidLine(u), ix, yy, iw, u.isSig() ? Face::Sans : Face::Mono);
            if (a.appearance >= 0) yy += row(draw, "Appearance", format("0x%04X  ", a.appearance) + appearanceName(a.appearance), ix, yy, iw);
            if (a.hasTxPower) yy += row(draw, "TX power level", format("%d dBm", a.txPower), ix, yy, iw);
            if (a.advInterval >= 0) yy += row(draw, "Adv. interval", format("%.2f ms (announced)", a.advInterval * 0.625), ix, yy, iw);
            if (a.connIntervalMin >= 0) {
                yy += row(draw, "Conn. interval", format("%.2f - %.2f ms", a.connIntervalMin * 1.25, a.connIntervalMax * 1.25), ix, yy, iw);
            }
            if (a.leRole >= 0) {
                static const char* const roles[] = {"peripheral only", "central only", "both, peripheral preferred", "both, central preferred"};
                yy += row(draw, "LE role", a.leRole < 4 ? roles[a.leRole] : format("%d", a.leRole), ix, yy, iw);
            }
            if (!a.uri.empty()) yy += row(draw, "URI", a.uri, ix, yy, iw);
            for (const ManufacturerData& m : a.manufacturer) {
                const char* company = companyName(m.company);
                yy += row(draw, "Manufacturer", format("0x%04X  %s", m.company, company ? company : "unknown company"), ix, yy, iw);
                yy += row(draw, "", hex(m.data, true), ix, yy, iw, Face::Mono, pal::dim);
            }
            for (const ServiceData& s : a.serviceData) {
                yy += row(draw, "Service data", uuidLine(s.uuid), ix, yy, iw, s.uuid.isSig() ? Face::Sans : Face::Mono);
                yy += row(draw, "", hex(s.data, true), ix, yy, iw, Face::Mono, pal::dim);
            }
            if (a.malformed) yy += row(draw, "Warning", "a length byte runs past the end of the payload", ix, yy, iw, Face::Sans, pal::amber);
            return yy - top;
        });

        section("RAW AD STRUCTURES", x, y, w, [&](bool draw, float top) {
            const float ix = x + U(kPad), iw = w - U(kPad) * 2;
            float yy = top;
            for (const AdStructure& s : a.structures) {
                const char* name = adTypeName(s.type);
                if (draw) {
                    drawText(format("0x%02X", s.type), ix, yy, U(11), pal::accent, Face::Mono);
                    drawText(name ? name : "Unknown type", ix + U(40), yy, U(11.5f), pal::text);
                    drawTextRight(format("@%zu  %zu B", s.offset, s.data.size()), ix + iw, yy, U(10), pal::faint, Face::Mono);
                }
                yy += U(18);
                yy += drawWrapped(s.data.empty() ? "(empty)" : hex(s.data, true), ix, yy, U(10.5f), pal::dim, iw, Face::Mono, draw) + U(8);
            }
            if (draw) drawText(format("%zu bytes in total", d.last.payload.size()), ix, yy, U(10), pal::faint);
            return yy + U(14) - top;
        });
    }

    // ---- GATT
    if (d.transports & kLe) {
        section("GATT", x, y, w, [&](bool draw, float top) {
            const float ix = x + U(kPad), iw = w - U(kPad) * 2;
            float yy = top;
            const bool mine = app.gattAddress == d.address;
            const bool running = mine && !app.gatt.finished && !app.gattText.empty();
            if (!d.last.connectable) {
                yy += drawWrapped("This device advertises as non-connectable: it only broadcasts.", ix, yy, U(11.5f), pal::dim, iw,
                                  Face::Sans, draw) + U(8);
            }
            if (draw) {
                toggle({ix, yy, iw, U(40)}, "Read every characteristic", "protected ones make Android ask to pair", app.gattReadAll);
            }
            yy += U(48);
            if (draw && button({ix, yy, iw, U(40)}, running ? "Inspecting…" : "Connect and read services", true, !running && d.last.connectable)) {
                if (platform::inspect(d.address, app.gattReadAll)) {
                    app.gattAddress = d.address;
                    app.gattText.clear();
                    app.gatt = GattReport();
                }
            }
            yy += U(50);
            if (!mine) {
                yy += drawWrapped("Connects, discovers the services, reads the public values (name, maker, firmware, battery) "
                                  "and disconnects. Nothing is written.",
                                  ix, yy, U(10.5f), pal::faint, iw, Face::Sans, draw);
                return yy - top;
            }
            const GattReport& g = app.gatt;
            if (!g.progress.empty() && !g.finished) yy += row(draw, "Status", g.progress, ix, yy, iw, Face::Sans, pal::accent);
            if (!g.error.empty()) yy += row(draw, "Error", g.error, ix, yy, iw, Face::Sans, pal::red);
            if (g.finished && g.error.empty()) yy += row(draw, "Status", format("done, %zu services", g.services.size()), ix, yy, iw, Face::Sans, pal::green);
            for (const GattService& s : g.services) {
                yy += U(6);
                const char* name = s.uuid.isSig() ? serviceName(s.uuid.shortValue()) : nullptr;
                if (draw) {
                    roundRect({ix, yy, U(3), U(14)}, U(1.5f), pal::accent);
                    drawTextFit(name ? name : "Custom service", ix + U(10), yy, U(12.5f), pal::text, iw - U(80), Face::Bold);
                    drawTextRight(s.primary ? "primary" : "secondary", ix + iw, yy + U(1), U(9.5f), pal::faint);
                }
                yy += U(18);
                if (draw) drawTextFit(s.uuid.text(), ix + U(10), yy, U(10), pal::dim, iw - U(10), Face::Mono);
                yy += U(18);
                for (const GattCharacteristic& c : s.characteristics) {
                    const char* cname = c.uuid.isSig() ? characteristicName(c.uuid.shortValue()) : nullptr;
                    const float cx = ix + U(18), cw = iw - U(18);
                    if (draw) {
                        drawTextFit(cname ? cname : c.uuid.text(), cx, yy, U(11.5f), pal::text, cw, cname ? Face::Sans : Face::Mono);
                    }
                    yy += U(16);
                    if (draw) drawTextFit(propertiesText(c.properties), cx, yy, U(9.5f), pal::violet, cw);
                    yy += U(14);
                    if (c.read) {
                        const std::string value = c.status == 0 ? formatValue(c.uuid, c.value)
                                                                : format("read failed (status %d%s)", c.status,
                                                                         c.status == 5 || c.status == 15 ? ", needs pairing" : "");
                        yy += drawWrapped(value, cx, yy, U(11), c.status == 0 ? pal::teal : pal::amber, cw, Face::Mono, draw);
                    }
                    for (const Uuid& desc : c.descriptors) {
                        const char* dname = desc.isSig() ? descriptorName(desc.shortValue()) : nullptr;
                        if (draw) drawTextFit(std::string("• ") + (dname ? dname : desc.text()), cx + U(8), yy, U(10), pal::faint, cw - U(8));
                        yy += U(14);
                    }
                    yy += U(6);
                }
            }
            return yy - top;
        });
    }

    app.detailScroll.content = y - start + U(10);
    endClip();
}
