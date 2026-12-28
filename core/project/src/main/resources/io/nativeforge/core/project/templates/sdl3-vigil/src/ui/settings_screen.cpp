#include "ui/settings_screen.h"

#include <array>

#include "ui/theme.h"
#include "ui/words.h"

namespace vigil::ui {
namespace {

using vision::Kind;

constexpr std::array<std::string_view, 2> kAnalysts = {"Automatic", "Phone only"};
constexpr std::array<std::string_view, 3> kStreams = {"Light", "Standard", "Sharp"};
constexpr std::array<std::string_view, 3> kVideos = {"480p", "720p", "1080p"};
constexpr std::array<std::string_view, 4> kSensitivities = {"Low", "Normal", "High", "Max"};
constexpr std::array<std::string_view, 2> kCameras = {"Back", "Front"};
constexpr std::array<std::string_view, 4> kQuiet = {"3 s", "6 s", "15 s", "30 s"};
constexpr std::array<uint8_t, 4> kQuietSeconds = {3, 6, 15, 30};
constexpr std::array<std::string_view, 4> kSpaces = {"512 MB", "1 GB", "4 GB", "8 GB"};
constexpr std::array<uint16_t, 4> kSpaceMegabytes = {512, 1024, 4096, 8192};

// -1 when it is none of them, which the web panel can choose.
template <typename Values, typename Value>
int indexOf(const Values& values, Value wanted) {
    for (size_t i = 0; i < values.size(); i++) {
        if (values[i] == wanted) return static_cast<int>(i);
    }
    return -1;
}

std::string describe(storage::StreamQuality quality) {
    const storage::StreamProfile& profile = profileOf(quality);
    return std::to_string(profile.longSide) + " × " + std::to_string(profile.shortSide) + ", " + std::to_string(profile.framesPerSecond) + " per second";
}

}  // namespace

void SettingsScreen::draw(Gui& gui, const Rect& area) {
    const storage::Settings before = context_.station.guard().settings();
    storage::Settings changed = before;
    vision::DetectionSettings& detection = changed.detection;

    gui.beginColumn("settings", area);
    gui.gap();
    gui.heading("Who looks at the pictures");
    if (const auto index = gui.choice(kAnalysts, static_cast<int>(before.analysis))) changed.analysis = static_cast<storage::AnalysisBy>(*index);
    gui.paragraph("Automatic: the ESP32 while it answers, this phone the rest of the time. Both work the same way.", color::muted, Font::Small);

    gui.heading("Analysed pictures");
    if (const auto index = gui.choice(kStreams, static_cast<int>(before.stream))) changed.stream = static_cast<storage::StreamQuality>(*index);
    gui.paragraph(describe(before.stream) + ". Sharp ones show people further away. An ESP32 needs PSRAM for them; others get Standard.", color::muted,
                  Font::Small);

    gui.heading("Recorded video");
    if (const auto index = gui.choice(kVideos, static_cast<int>(before.video))) changed.video = static_cast<storage::VideoQuality>(*index);
    if (const auto index = gui.choice(kCameras, before.frontCamera ? 1 : 0)) changed.frontCamera = *index == 1;

    gui.heading("What starts a recording");
    for (const Kind kind : {Kind::Person, Kind::Motion, Kind::Light, Kind::Tamper}) {
        if (gui.toggle(nameOf(kind), (before.detection.kinds & bitOf(kind)) != 0)) detection.kinds ^= bitOf(kind);
    }

    gui.heading("Sensitivity");
    if (const auto index = gui.choice(kSensitivities, static_cast<int>(before.detection.sensitivity))) {
        detection.sensitivity = static_cast<vision::Sensitivity>(*index);
    }
    if (before.detection.sensitivity == vision::Sensitivity::Max) {
        gui.paragraph("Max also records faint shadows and other small changes, as Movement. Expect many more recordings.", color::muted, Font::Small);
    }
    gui.heading("Stop after so long without anything");
    if (const auto index = gui.choice(kQuiet, indexOf(kQuietSeconds, before.detection.quietSeconds))) {
        detection.quietSeconds = kQuietSeconds[static_cast<size_t>(*index)];
    }
    gui.heading("Space for recordings");
    if (const auto index = gui.choice(kSpaces, indexOf(kSpaceMegabytes, before.storageLimitMb))) {
        changed.storageLimitMb = kSpaceMegabytes[static_cast<size_t>(*index)];
    }
    gui.gap();
    gui.endColumn();

    if (changed == before) return;
    // Changing what is recorded can blind the camera as well as disarming it can.
    context_.owner.open("Change the settings", [this, changed] { context_.station.guard().change(changed, "on the phone"); });
}

}  // namespace vigil::ui
