#include "edit/operations.h"
#include "studio/cover.h"
#include "studio/silence.h"
#include "ui/panels.h"

namespace kortavo::ui::panels {
namespace {

using studio::Session;
using timeline::Project;

constexpr Micros kFrame = kSecond / 30;

// What is needed now and then, each as one button. A new one is a line in `kUtilities`.
struct Utility {
    Icon icon;
    std::string_view label;
    void (*run)(Desk&);
};

void savePicture(Desk& desk) {
    Session& session = desk.session();
    studio::saveStill(desk.host().tools(), desk.host().worker(), session.project(), session.playhead(), [&session](const Status& status, const std::string& place) {
        if (status.ok()) session.say("Saved in " + place);
        else session.say(status);
    });
}

void rename(Desk& desk) {
    Session& session = desk.session();
    desk.host().ask(Dialog::prompt("Rename project", session.project().name, "Rename", [&session](const std::string& name) { session.change([&](Project& project) { project.name = name; }); }));
}

void duplicate(Desk& desk) {
    Session& session = desk.session();
    session.save();
    const Status status = desk.host().tools().store.duplicate(session.id());
    if (status.ok()) session.say("The copy is in the list of projects");
    else session.say(status);
}

void muteVideos(Desk& desk) {
    Session& session = desk.session();
    bool sounds = false;
    for (const timeline::Clip& clip : session.project().main().clips) sounds |= !clip.sound.muted;
    session.change([sounds](Project& project) {
        for (timeline::Clip& clip : project.main().clips) clip.sound.muted = sounds;
    });
    session.say(sounds ? "The videos are silent now" : "The videos can be heard again");
}

template <int direction>
void step(Desk& desk) {
    Session& session = desk.session();
    session.pause();
    session.seek(session.playhead() + direction * kFrame);
}

void clearMarkers(Desk& desk) {
    Session& session = desk.session();
    if (session.project().markers.empty()) session.say("Tap the head of the playhead to mark a moment");
    else session.change([](Project& project) { project.markers.clear(); });
}

void evenPictures(Desk& desk) {
    Session& session = desk.session();
    desk.host().ask(Dialog::prompt("Seconds for every photo", "3", "Set", [&session](const std::string& text) {
        const double seconds = std::strtod(text.c_str(), nullptr);
        if (seconds < 0.1 || seconds > 3600) return;
        int count = 0;
        session.change([&](Project& project) { count = edit::setPictureTimes(project, fromSeconds(seconds)); });
        session.say(count == 0 ? "There are no photos in the main track" : std::to_string(count) + " photos changed");
    }));
}

void showDetails(Desk& desk) {
    const Project& project = desk.session().project();
    size_t clips = 0;
    for (const timeline::Track& track : project.tracks) clips += track.clips.size();
    desk.host().ask(Dialog::confirm(project.name,
                                    "Length: " + preciseClockText(project.duration()) + "\nFormat: " + std::to_string(project.canvas.ratioWidth) + ":" + std::to_string(project.canvas.ratioHeight) +
                                        "\nTracks: " + std::to_string(project.tracks.size()) + "\nClips: " + std::to_string(clips) + "\nImported files: " + std::to_string(project.assets.size()),
                                    "Close", [] {}));
}

template <bool storage::Preferences::* member>
void toggle(Desk& desk) {
    desk.host().tools().preferences.change([](storage::Preferences& to) { to.*member = !(to.*member); });
}

constexpr Utility kUtilities[] = {
    {Icon::Settings, "Settings", [](Desk& desk) { desk.showSettings(); }},
    {Icon::Split, "Cut silences", [](Desk& desk) { studio::cutSilences(desk.session(), desk.host().worker()); }},
    {Icon::Snapshot, "Picture", savePicture},
    {Icon::Mute, "Mute videos", muteVideos},
    {Icon::Picture, "Photo times", evenPictures},
    {Icon::Ratio, "Format", [](Desk& desk) { desk.open(canvas(desk)); }},
    {Icon::Crop, "Thirds", toggle<&storage::Preferences::thirds>},
    {Icon::Mask, "Safe areas", toggle<&storage::Preferences::safeAreas>},
    {Icon::Level, "Scopes", toggle<&storage::Preferences::scopes>},
    {Icon::Previous, "Frame back", step<-1>},
    {Icon::Next, "Frame on", step<1>},
    {Icon::Beat, "Clear marks", clearMarkers},
    {Icon::Caption, "Captions", [](Desk& desk) { desk.open(captions(desk)); }},
    {Icon::Edit, "Rename", rename},
    {Icon::Duplicate, "Copy", duplicate},
    {Icon::Film, "Details", showDetails},
};

class UtilityPanel final : public Panel {
public:
    using Panel::Panel;

    std::string_view title() const override { return "Utilities"; }
    float height() const override { return 290; }

    void draw(Painter& p, Rect rect) override {
        constexpr size_t kColumns = 4;
        const float gap = p.u(8), width = (rect.w - gap * (kColumns - 1)) / kColumns, height = p.u(58);
        const Painter::Clipped clipped = p.clip(rect);
        p.scroll(rect, scroll_, static_cast<float>((std::size(kUtilities) + kColumns - 1) / kColumns) * (height + gap), Axis::Down);
        const storage::Preferences& preferences = host().tools().preferences.get();
        for (size_t i = 0; i < std::size(kUtilities); i++) {
            const Utility& utility = kUtilities[i];
            const Rect place{rect.x + static_cast<float>(i % kColumns) * (width + gap), rect.y + static_cast<float>(i / kColumns) * (height + gap) - scroll_.at, width, height};
            if (!p.visible(place)) continue;
            const bool on = (utility.label == "Thirds" && preferences.thirds) || (utility.label == "Safe areas" && preferences.safeAreas) || (utility.label == "Scopes" && preferences.scopes);
            p.canvas.fill(place, on ? color::accent : color::raised, p.u(radius::medium));
            Rect inner = place.inset(p.u(3), p.u(6));
            p.icon(inner.cutTop(p.u(26)), utility.icon, on ? color::onAccent : color::text);
            p.label(inner, utility.label, Font::Small, on ? color::onAccent : color::muted, Side::Center);
            p.onTap(place, [this, &utility] { utility.run(desk_); });
        }
    }

private:
    Scroll scroll_;
};

}  // namespace

void goToTime(Desk& desk) {
    Session& session = desk.session();
    session.pause();
    desk.host().ask(Dialog::prompt("Go to second", std::to_string(session.playhead() / kSecond), "Go", [&session](const std::string& text) { session.seek(fromSeconds(std::strtod(text.c_str(), nullptr))); }));
}

PanelPtr utilities(Desk& desk) { return std::make_unique<UtilityPanel>(desk); }

}  // namespace kortavo::ui::panels
