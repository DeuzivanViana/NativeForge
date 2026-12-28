#include "ui/access_screen.h"

#include "base/clock.h"
#include "ui/theme.h"
#include "ui/words.h"

namespace vigil::ui {

void AccessScreen::draw(Gui& gui, const Rect& area) {
    gui.beginColumn("access", area);
    gui.gap();
    if (context_.owner.isOpen()) {
        drawPanel(gui);
        gui.gap();
        drawDevice(gui);
        gui.gap();
        drawKeys(gui);
    } else {
        confirmsReset_ = false;
        message_.clear();
        gui.heading("For the owner");
        gui.paragraph("The code of the web panel and the key of the ESP32 open what this camera sees. Unlock them the way you unlock the phone.", color::muted);
        gui.gap();
        if (gui.button("Unlock", Gui::Style::Primary)) context_.owner.open("Show the access codes", [] {});
    }
    gui.gap();
    gui.endColumn();
}

void AccessScreen::drawPanel(Gui& gui) {
    security::AccessControl& access = context_.station.access();
    const int64_t now = wallSeconds();
    gui.heading("Web panel");
    const auto addresses = context_.station.panelAddresses();
    if (addresses.empty()) {
        gui.paragraph("Connect the phone to a Wi-Fi network, or turn on its hotspot.", color::problem);
        return;
    }
    gui.paragraph("In a browser on the same network, open", color::muted);
    for (const std::string& address : addresses) gui.paragraph(address, color::text, Font::Code);
    if (const std::string code = access.code(now); !code.empty()) {
        gui.gap(size::small);
        const Rect box = gui.next(64);
        gui.canvas().fill(box, color::surface, gui.px(size::radius));
        gui.textIn(box, security::readableCode(code), Font::Large, color::text, 0.5f);
        gui.gap(size::small);
        gui.paragraph("Works once, for five minutes. The browser warns about the certificate the first time, because the phone made it itself: compare it with "
                      "the fingerprint below before you go on.",
                      color::muted, Font::Small);
    }
    if (gui.button(access.code(now).empty() ? "Show an access code" : "New code", Gui::Style::Primary)) access.issueCode(now);
    gui.gap(4);
    gui.paragraph("Certificate, SHA-256", color::muted, Font::Small);
    gui.paragraph(context_.station.identity().readableFingerprint(), color::text, Font::Code);
    if (const auto sessions = access.sessions(now); !sessions.empty()) {
        gui.fact("Browsers with access", std::to_string(sessions.size()));
        if (gui.button("Log out every browser", Gui::Style::Danger)) access.logoutEveryone();
    }
}

void AccessScreen::drawDevice(Gui& gui) {
    watch::PairingDesk& pairing = context_.station.pairing();
    const watch::DeviceStatus device = context_.station.link().status();
    const int64_t now = wallSeconds();
    gui.heading("ESP32");
    if (device.connected) {
        gui.fact(device.name, device.address);
        gui.fact("Connected for", duration(now - device.since));
        gui.fact("Wi-Fi signal", std::to_string(device.health.signal) + " dBm");
    } else {
        gui.fact("State", pairing.isPaired() ? "Paired, not connected" : "Not paired");
    }
    if (const std::string line = pairing.line(now); !line.empty()) {
        gui.paragraph("Connect the ESP32 to a computer, open the Serial Monitor at 115200 baud and paste the pairing line. The web panel shows it under "
                      "Security for " + duration(pairing.secondsLeft(now)) + " more.",
                      color::text);
        if (gui.button("Copy the line")) context_.phone.copy(line);
        if (gui.button("Done")) pairing.close();
    } else if (gui.button(pairing.isPaired() ? "Pair another ESP32 instead" : "Pair an ESP32")) {
        message_ = pairing.open(now) ? "" : "Connect the phone to a Wi-Fi network first.";
    }
    if (!message_.empty()) gui.paragraph(message_, color::problem);
}

void AccessScreen::drawKeys(Gui& gui) {
    gui.heading("Keys");
    gui.fact("Kept in", context_.station.keyPlace());
    if (!context_.station.isKeyProtected()) {
        gui.paragraph("The Android Keystore does not work here, so only Android's separation of apps protects the recordings.", color::problem, Font::Small);
    }
    if (!confirmsReset_) {
        if (gui.button("Make new keys", Gui::Style::Danger)) confirmsReset_ = true;
        return;
    }
    gui.paragraph("The phone gets a new certificate, every browser is logged out and the ESP32 has to be paired again. The recordings stay.", color::text);
    if (gui.button("Make new keys now", Gui::Style::Danger)) {
        context_.station.resetSecurity();
        confirmsReset_ = false;
    } else if (gui.button("Cancel")) {
        confirmsReset_ = false;
    }
}

}  // namespace vigil::ui
