#include "ui/events_screen.h"

#include <algorithm>
#include <array>

#include "ui/theme.h"
#include "ui/words.h"

namespace vigil::ui {
namespace {

constexpr std::array<std::string_view, 2> kPages = {"Recordings", "Journal"};
constexpr size_t kMostRows = 100;
constexpr float kRow = 52;

void drawRow(Gui& gui, const std::string& first, const std::string& second, Color mark) {
    Rect row = gui.next(kRow);
    const Rect dot = row.cutLeft(gui.px(22));
    gui.canvas().fill({dot.x, row.y + gui.px(14), gui.px(10), gui.px(10)}, mark, gui.px(3));
    gui.canvas().fill({row.x, row.bottom() - 1, row.w, 1}, color::line, 0);
    const float half = row.h / 2;
    gui.textIn({row.x, row.y + gui.px(5), row.w, half - gui.px(5)}, first, Font::Body, color::text);
    gui.textIn({row.x, row.y + half, row.w, half - gui.px(5)}, second, Font::Small, color::muted);
}

}  // namespace

void EventsScreen::draw(Gui& gui, const Rect& area) {
    gui.beginColumn("events", area);
    gui.gap();
    if (const auto page = gui.choice(kPages, journal_ ? 1 : 0)) journal_ = *page == 1;
    if (journal_) drawJournal(gui);
    else drawRecordings(gui);
    gui.gap();
    gui.endColumn();
}

void EventsScreen::drawRecordings(Gui& gui) {
    const storage::ClipStore& clips = context_.station.clips();
    const auto list = clips.list();
    if (list.empty()) {
        gui.paragraph("Nothing was recorded yet.", color::muted);
        return;
    }
    gui.paragraph(std::to_string(list.size()) + " recordings, " + sizeText(clips.usedBytes()) + ", encrypted. Watch them in the web panel: see Access.",
                  color::muted, Font::Small);
    for (size_t i = 0; i < std::min(list.size(), kMostRows); i++) {
        const storage::ClipInfo& clip = list[i];
        std::string details = dayAndTime(clip.startedAt) + ", ";
        details += clip.videoSize > 0 ? duration(clip.duration / 1000) + ", " + sizeText(clip.videoSize) : "picture only";
        drawRow(gui, std::string(nameOf(clip.kind)) + ", " + std::to_string(clip.confidence) + "% sure", details, colorOf(clip.kind));
    }
}

void EventsScreen::drawJournal(Gui& gui) {
    for (const storage::JournalEntry& entry : context_.station.journal().latest(kMostRows)) {
        const Color mark = entry.topic == storage::Topic::Security ? color::problem : entry.topic == storage::Topic::Alarm ? color::text : color::line;
        drawRow(gui, entry.text, dayAndTime(entry.time), mark);
    }
}

}  // namespace vigil::ui
