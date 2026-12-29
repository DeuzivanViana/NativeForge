#include "ui/settings_view.h"

#include "ui/export_choices.h"
#include "ui/formats.h"
#include "ui/panel.h"

namespace kortavo::ui {

using storage::Preferences;

void SettingsView::draw(Painter& p, const Rect& rect) {
    storage::PreferencesFile& file = host_.tools().preferences;
    const Preferences& now = file.get();
    Column rows(p, rect, scroll_, length_);
    const auto heading = [&](std::string_view text) { p.label(rows.row(40).movedBy(0, p.u(4)), text, Font::Small, color::muted); };
    const auto choice = [&](std::string_view name, std::span<const std::string_view> labels, int current, Scroll& scroll, std::function<void(Preferences&, int)> set) {
        p.label(rows.row(30), name);
        p.chips(rows.row(36).inset(0, p.u(1)), labels, current, scroll, [&file, set = std::move(set)](int i) { file.change([&](Preferences& to) { set(to, i); }); });
        rows.row(6);
    };
    const auto toggle = [&](std::string_view name, bool Preferences::* member) {
        p.toggle(rows.row(44), name, now.*member, [&file, member] { file.change([member](Preferences& to) { to.*member = !(to.*member); }); });
    };

    heading("Appearance");
    static constexpr std::array<std::string_view, 3> kLooks{"As the phone", "Dark", "Light"};  // as Preferences::Look
    choice("Theme", kLooks, static_cast<int>(now.look), looks_, [](Preferences& to, int i) { to.look = static_cast<Preferences::Look>(i); });

    heading("Editing");
    toggle("Clips snap to each other", &Preferences::snapping);
    toggle("Vibrate when something snaps", &Preferences::vibration);
    toggle("Lines of thirds over the preview", &Preferences::thirds);
    toggle("Where TikTok and Reels put their buttons", &Preferences::safeAreas);
    static constexpr std::array<std::string_view, 3> kPreviews{"Automatic", "Original", "Fast"};  // as Preferences::Preview
    choice("Quality of the preview", kPreviews, static_cast<int>(now.preview), previews_, [](Preferences& to, int i) { to.preview = static_cast<Preferences::Preview>(i); });
    p.paragraph(rows.row(44), "Automatic and Fast show small copies of large videos. The exported movie is always made from the originals.", Font::Small, color::faint);

    heading("New projects");
    toggle("Format of the first video", &Preferences::formatOfFirst);
    std::array<std::string_view, kFormats.size()> ratios;
    int current = -1;
    for (size_t i = 0; i < kFormats.size(); i++) {
        ratios[i] = kFormats[i].ratio;
        if (kFormats[i].width == now.ratioWidth && kFormats[i].height == now.ratioHeight) current = static_cast<int>(i);
    }
    if (!now.formatOfFirst) choice("Format", ratios, current, formats_, [](Preferences& to, int i) {
        to.ratioWidth = kFormats[static_cast<size_t>(i)].width;
        to.ratioHeight = kFormats[static_cast<size_t>(i)].height;
    });

    heading("Export");
    choice("Resolution", kSideNames, placeOf(kSides, now.shortSide), sizes_, [](Preferences& to, int i) { to.shortSide = kSides[static_cast<size_t>(i)]; });
    choice("Frames per second", kRateNames, placeOf(kRates, now.framesPerSecond), rates_, [](Preferences& to, int i) { to.framesPerSecond = kRates[static_cast<size_t>(i)]; });
    choice("Format", kCodecNames, now.codec, codecs_, [](Preferences& to, int i) { to.codec = i; });

    heading("This phone");
    const auto fact = [&](std::string_view name, const std::string& value) {
        Rect row = rows.row(30);
        p.label(row.cutLeft(p.u(110)), name, Font::Small, color::muted);
        p.label(row, value.empty() ? "Unknown" : value, Font::Small, color::text, Side::Right);
    };
    fact("Graphics chip", host_.tools().graphics.name());
    fact("H.264 encoder", host_.tools().writers.encoderName(media::VideoCodec::H264));
    fact("H.265 encoder", host_.tools().writers.encoderName(media::VideoCodec::Hevc));
    rows.row(36);  // the round button of the first page stands before the end
}

}  // namespace kortavo::ui
